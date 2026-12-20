#include "modules/visual/esp/ESP.hpp"
#include "rendering/ui/Theme.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "modules/combat/hitBoxes/HitBoxes.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/FormattedText.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace canvas = rendering::ui::canvas;

// living entities grow their box by this much when picked (java's collision border)
constexpr float kCollisionBorder = 0.1F;
constexpr float kNameScale = 0.9F;
constexpr std::string_view kSection = "\xC2\xA7";

float alpha_of(ImU32 color) {
    return static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0F;
}

ImU32 inverse(ImU32 color, int alpha) {
    const ImU32 r = 255 - ((color >> IM_COL32_R_SHIFT) & 0xFF);
    const ImU32 g = 255 - ((color >> IM_COL32_G_SHIFT) & 0xFF);
    const ImU32 b = 255 - ((color >> IM_COL32_B_SHIFT) & 0xFF);
    return IM_COL32(r, g, b, alpha);
}

// drops everything outside ascii except the section sign, like the display name filter
std::string ascii_only(std::string_view text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text.substr(at, kSection.size()) == kSection) {
            out += kSection;
            ++at;
        } else if (static_cast<unsigned char>(text[at]) < 0x80) {
            out += text[at];
        }
    }
    return out;
}

void strips(ImDrawList* draw, float left, float top, float right, float bottom, float width, ImU32 color) {
    draw->AddRectFilled({left, top}, {right, top + width}, color);
    draw->AddRectFilled({left, top}, {left + width, bottom}, color);
    draw->AddRectFilled({right - width, top}, {right, bottom}, color);
    draw->AddRectFilled({left, bottom - width}, {right, bottom}, color);
}

void shifted_box(const ESP::Shown& player, float expansion, float* low, float* high) {
    float shift[3]{};
    if (!rendering::world::render_offset(player.identifier, player.position, shift)) {
        const float behind = 1.0F - rendering::world::partial_tick();
        for (int axis = 0; axis < 3; ++axis) {
            shift[axis] = -player.delta[axis] * behind;
        }
    }
    for (int axis = 0; axis < 3; ++axis) {
        low[axis] = player.low[axis] + shift[axis] - expansion;
        high[axis] = player.high[axis] + shift[axis] + expansion;
    }
}

float hitbox_expansion() {
    const auto* boxes = Manager::instance().find<combat::HitBoxes>();
    return boxes != nullptr && boxes->is_enabled() ? boxes->expansion() : 0.0F;
}

}

ESP::ESP() : Base("visual.esp", "ESP", Category::visual) {
    describe("Extra Sensory Perception\nRenders an ESP on selected targets.");
    for (setting::Base* setting :
         std::initializer_list<setting::Base*>{&shader_players_, &shader_mobs_, &shader_animals_, &shader_crystals_,
                                               &shader_hands_, &fill_alpha_, &outline_alpha_, &line_width_})
        setting->depends_on(mode_, {3});
    player_color_.depends_on(mode_, {0, 1, 2});
    hitbox_.depends_on(mode_, {0});
    show_normal_.depends_on(hitbox_);
    bounding_box_.depends_on(mode_, {1});
    priority_only_.depends_on(bounding_box_);
    health_bar_.depends_on(mode_, {1});
    name_.depends_on(mode_, {1});
    use_display_name_.depends_on(name_);
    show_background_.depends_on(name_);
    player_color_.describe("Color of the ESP on players that have no team or friend color");
    mode_.describe(
        "3D - outlines the box around each player in the world\n2D - draws a flat box around each player on screen\n"
        "Bone - outlines each body part of the player's model\n"
        "Shader - native model mask with an eight-neighbor outline and translucent fill");
    hitbox_.describe("Shows the current entity hitbox size.\n(HitBoxes expansion visible)\n(3D Only)");
    show_normal_.describe("Shows the true entity hitbox size.\n(3D Only)");
    bounding_box_.describe("Shows an ESP box that wraps around the players BoundingBox.");
    priority_only_.describe("Only shows the ESP box on friends/enemies.");
    health_bar_.describe("Shows a healthbar next to the ESP box\nBedrock servers don't send other players' health, so "
                         "it stays empty on players");
    name_.describe("Shows a nametag above the ESP box");
    use_display_name_.describe("Shows the tab list display name.");
    show_background_.describe("Renders a box behind the text.");
    show_invisibles_.describe("Show invisibles.");
    hide_bots_.describe("Hides players the TargetFilter flags as bots");
}

ImU32 ESP::player_color() const {
    const auto& value = player_color_.value();
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

bool ESP::shows(std::uint32_t identifier) const {
    std::lock_guard lock(mutex_);
    return std::any_of(shown_.begin(), shown_.end(), [identifier](const Shown& player) {
        return player.identifier == identifier;
    });
}

void ESP::publish(std::vector<Shown> shown, const std::optional<rendering::world::CameraEye>& bone_eye) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
    bone_eye_ = bone_eye;
}

ESP::ShaderStyle ESP::shader_style() const {
    std::lock_guard lock(mutex_);
    return shader_style_;
}

void ESP::publish_shader() {
    ShaderStyle style;
    style.enabled = is_enabled() && mode_.index() == 3;
    style.players = shader_players_.value();
    style.mobs = shader_mobs_.value();
    style.animals = shader_animals_.value();
    style.crystals = shader_crystals_.value();
    style.invisibles = show_invisibles_.value();
    style.hands = shader_hands_.value();
    style.fill_alpha = static_cast<float>(fill_alpha_.value());
    style.outline_alpha = static_cast<float>(outline_alpha_.value());
    style.line_width = static_cast<float>(line_width_.value());
    const auto color = ImGui::ColorConvertU32ToFloat4(rendering::ui::theme::accent_at(0.0F));
    style.color = {color.x, color.y, color.z, 1};
    std::lock_guard lock(mutex_);
    shader_style_ = style;
}

void ESP::on_enable() {
    publish_shader();
}
void ESP::on_disable() {
    publish_shader();
}

void ESP::render() {
    publish_shader();
    if (mode_.index() == 3)
        return;
    // a game screen (inventory, forms, chests) frees the cursor and covers the world; the overlay would draw on top of
    // it
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked()) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(mutex_);
    if (mode_.index() == 0) {
        render_3d(draw, shown_);
    } else if (mode_.index() == 1) {
        render_2d(draw, shown_);
    } else {
        render_bones(draw, shown_);
    }
}

void ESP::render_3d(ImDrawList* draw, const std::vector<Shown>& shown) const {
    const float expansion = hitbox_expansion();
    const bool expanded = on(hitbox_);
    for (const Shown& player : shown) {
        float low[3]{};
        float high[3]{};
        shifted_box(player, kCollisionBorder + (expanded ? expansion : 0.0F), low, high);
        rendering::world::box_outline(draw, low, high, player.color, 1.5F);
        if (expansion <= 0.0F || !expanded || !on(show_normal_)) {
            continue;
        }
        shifted_box(player, kCollisionBorder, low, high);
        rendering::world::box_outline(draw, low, high, inverse(player.color, 70), 1.5F);
    }
}

void ESP::render_2d(ImDrawList* draw, const std::vector<Shown>& shown) const {
    // the box and name are laid out in gui units, one of ours a pixel of the menu's scale
    const float unit = canvas::u(1.0F);
    for (const Shown& player : shown) {
        float low[3]{};
        float high[3]{};
        shifted_box(player, kCollisionBorder, low, high);
        float left = 1.0e9F;
        float top = 1.0e9F;
        float right = -1.0e9F;
        float bottom = -1.0e9F;
        bool on_screen = true;
        for (int corner = 0; corner < 8 && on_screen; ++corner) {
            const float point[3]{corner & 1 ? high[0] : low[0], corner & 2 ? high[1] : low[1],
                                 corner & 4 ? high[2] : low[2]};
            ImVec2 projected{};
            on_screen = rendering::world::project(point, projected);
            left = std::min(left, projected.x);
            right = std::max(right, projected.x);
            top = std::min(top, projected.y);
            bottom = std::max(bottom, projected.y);
        }
        if (!on_screen) {
            continue;
        }
        const bool priority = player.friend_;
        if (on(bounding_box_) && (!on(priority_only_) || priority)) {
            const ImU32 border = IM_COL32(0, 0, 0, static_cast<int>(0.4F * alpha_of(player.color) * 255.0F));
            strips(draw, left, top, right, bottom, unit, border);
            strips(draw, left + unit, top + unit, right - unit, bottom - unit, unit, border);
            strips(draw, left + unit * 0.5F, top + unit * 0.5F, right - unit * 0.5F, bottom - unit * 0.5F, unit,
                   player.color);
        }
        // the health bar has nothing to fill: bedrock servers never send another player's health
        if (!on(name_)) {
            continue;
        }
        std::string label = !on(use_display_name_) || priority ? player.name : player.display_name;
        if (on(use_display_name_)) {
            label = ascii_only(label);
        }
        const float width = rendering::ui::formatted::game_width(unit * kNameScale, label);
        const float middle = right + (left - right) / 2.0F;
        if (on(show_background_)) {
            const ImU32 background = priority ? player.color : IM_COL32(0, 0, 0, 95);
            const float edge = (player.sneaking ? 1.5F : 0.5F) * unit;
            const ImU32 edge_color = player.sneaking ? IM_COL32(255, 0, 0, 200) : IM_COL32(0, 0, 0, 102);
            const ImVec2 min{middle - width / 2.0F - 1.5F * unit, top - 9.0F * unit};
            const ImVec2 max{middle + width / 2.0F + 1.5F * unit, top + 1.0F * unit};
            draw->AddRectFilled(min, max, edge_color);
            draw->AddRectFilled({min.x + edge, min.y + edge}, {max.x - edge, max.y - edge}, background);
        }
        rendering::ui::formatted::game_draw(draw, unit * kNameScale, {middle - width / 2.0F, top - 8.0F * unit},
                                            priority ? IM_COL32_WHITE : player.color, label);
    }
}

void ESP::bone_edge(int edge, int& from, int& to) {
    rendering::world::humanoid::edge(edge, from, to);
}

void ESP::bone_frame(const float* low, const float* high, float* origin, float& scale) {
    rendering::world::humanoid::frame(low, high, origin, scale);
}

void ESP::bone_corners(const Shown& player, const float* origin, float scale, int part, float (*out)[3]) {
    rendering::world::humanoid::corners(player, origin, scale, part, out);
}

void ESP::render_bones(ImDrawList* draw, const std::vector<Shown>& shown) const {
    const auto eye = rendering::world::rendered_camera_eye();
    if (!eye || !bone_eye_ || eye->player != bone_eye_->player || eye->registry != bone_eye_->registry) {
        return;
    }
    // F5 and detached cameras can jump while a mask from the previous eye is still waiting for the next scan.
    const auto& current = eye->position;
    const auto& scanned = bone_eye_->position;
    if (std::hypot(current[0] - scanned[0], current[1] - scanned[1], current[2] - scanned[2]) > 1.0F) {
        return;
    }
    for (const Shown& player : shown) {
        if (player.hidden.none()) {
            continue;
        }
        float low[3]{};
        float high[3]{};
        shifted_box(player, 0.0F, low, high);
        float origin[3]{};
        float scale = 0.0F;
        bone_frame(low, high, origin, scale);
        for (int part = 0; part < bone_parts; ++part) {
            float corners[8][3]{};
            bone_corners(player, origin, scale, part, corners);
            for (int edge = 0; edge < bone_edges; ++edge) {
                int from = 0;
                int to = 0;
                bone_edge(edge, from, to);
                for (int piece = 0; piece < bone_pieces; ++piece) {
                    if (!player.hidden[(part * bone_edges + edge) * bone_pieces + piece]) {
                        continue;
                    }
                    float start[3]{};
                    float end[3]{};
                    for (int axis = 0; axis < 3; ++axis) {
                        const float span = corners[to][axis] - corners[from][axis];
                        start[axis] = corners[from][axis] + span * static_cast<float>(piece) / bone_pieces;
                        end[axis] = corners[from][axis] + span * static_cast<float>(piece + 1) / bone_pieces;
                    }
                    rendering::world::line(draw, start, end, player.color, 1.0F);
                }
            }
        }
    }
}

const Registration<ESP> registration;

}
