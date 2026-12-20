#pragma once

#include "modules/Base.hpp"
#include "rendering/world/Humanoid.hpp"
#include "rendering/world/View.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <imgui.h>

#include <array>
#include <bitset>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class ESP final : public Base {
public:
    // Bone: every edge of every model cube is split in pieces, and only the pieces behind blocks are drawn
    static constexpr int bone_parts = 6;
    static constexpr int bone_edges = 12;
    static constexpr int bone_pieces = 4;

    // one player as the game thread last saw it
    struct Shown : rendering::world::humanoid::Pose {
        std::uint32_t identifier = 0;
        float position[3]{};
        float delta[3]{};
        float low[3]{};
        float high[3]{};
        ImU32 color = 0;
        bool friend_ = false;
        bool sneaking = false;
        // [part][edge][piece], set where the piece is hidden from the eye by a block
        std::bitset<bone_parts * bone_edges * bone_pieces> hidden;
        // the account name, or the friend's alias
        std::string name;
        // the name tag as the server formats it, colour codes and all
        std::string display_name;
    };

    struct ShaderStyle {
        bool enabled = false;
        bool players = true;
        bool mobs = false;
        bool animals = false;
        bool crystals = false;
        bool invisibles = false;
        bool hands = false;
        float fill_alpha = 0.22F;
        float outline_alpha = 1.0F;
        float line_width = 1.75F;
        std::array<float, 4> color{1, 1, 1, 1};
    };
    ESP();
    [[nodiscard]] ShaderStyle shader_style() const;

    // the eight corners of one model cube in the world, the model standing on `origin` and `scale` blocks a pixel
    static void bone_corners(const Shown& player, const float* origin, float scale, int part, float (*out)[3]);
    // the two corner indices an edge joins
    static void bone_edge(int edge, int& from, int& to);
    // where the model stands and how big it is, from a player's box
    static void bone_frame(const float* low, const float* high, float* origin, float& scale);

    void render() override;

    [[nodiscard]] bool show_invisibles() const {
        return show_invisibles_.value();
    }
    [[nodiscard]] bool hide_bots() const {
        return hide_bots_.value();
    }
    [[nodiscard]] bool bones() const {
        return mode_.index() == 2;
    }
    [[nodiscard]] ImU32 player_color() const;
    // the 2D name stands in for the game's own name tag, which gets hidden on these players
    [[nodiscard]] bool replaces_name_tags() const {
        return mode_.index() == 1 && on(name_);
    }
    [[nodiscard]] bool shows(std::uint32_t identifier) const;
    void publish(std::vector<Shown> shown, const std::optional<rendering::world::CameraEye>& bone_eye = std::nullopt);

private:
    void on_enable() override;
    void on_disable() override;
    void publish_shader();
    void render_3d(ImDrawList* draw, const std::vector<Shown>& shown) const;
    void render_2d(ImDrawList* draw, const std::vector<Shown>& shown) const;
    void render_bones(ImDrawList* draw, const std::vector<Shown>& shown) const;
    [[nodiscard]] bool on(const setting::Boolean& setting) const {
        return setting.visible() && setting.value();
    }

    setting::Mode mode_{*this, "mode", "Mode", {"3D", "2D", "Bone", "Shader"}};
    setting::Boolean shader_players_{*this, "shader_players", "Players", true};
    setting::Boolean shader_mobs_{*this, "shader_mobs", "Mobs", false};
    setting::Boolean shader_animals_{*this, "shader_animals", "Animals", false};
    setting::Boolean shader_crystals_{*this, "shader_crystals", "Crystals", false};
    setting::Boolean shader_hands_{*this, "shader_hands", "Hands", false};
    setting::Number fill_alpha_{*this, "shader_fill_alpha", "Fill Alpha", 0.22, 0, 1, 0.01};
    setting::Number outline_alpha_{*this, "shader_outline_alpha", "Outline Alpha", 1, 0, 1, 0.01};
    setting::Number line_width_{*this, "shader_line_width", "Line Width", 1.75, 0.5, 4, 0.05};
    ShaderStyle shader_style_;
    setting::Color player_color_{
        *this, "player_color", "Player Color", {36.0F / 255.0F, 191.0F / 255.0F, 100.0F / 255.0F, 1.0F}};
    setting::Boolean hitbox_{*this, "hitbox", "Hitbox", false};
    setting::Boolean show_normal_{*this, "show_normal", "Show Normal", false};
    setting::Boolean bounding_box_{*this, "bounding_box", "Bounding Box", true};
    setting::Boolean priority_only_{*this, "priority_only", "Priority Only", false};
    setting::Boolean health_bar_{*this, "health_bar", "Health Bar", false};
    setting::Boolean name_{*this, "name", "Name", false};
    setting::Boolean use_display_name_{*this, "use_display_name", "Use Displayname", false};
    setting::Boolean show_background_{*this, "show_background", "Show Background", false};
    setting::Boolean show_invisibles_{*this, "invisibles", "Invisibles", false};
    setting::Boolean hide_bots_{*this, "hide_bots", "Hide Bots", false};

    mutable std::mutex mutex_;
    std::vector<Shown> shown_;
    std::optional<rendering::world::CameraEye> bone_eye_;
};

}
