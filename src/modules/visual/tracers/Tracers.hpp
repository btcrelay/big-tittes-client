#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Range.hpp"

#include <imgui.h>

#include <cstdint>
#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class Tracers final : public Base {
public:
    // one line as the game thread last worked it out
    struct Shown {
        std::uint32_t identifier = 0;
        float position[3]{};
        float delta[3]{};
        // feet in the middle of the box, and how high the eyes sit above them
        float feet[3]{};
        float eye_height = 0.0F;
        ImU32 color = 0;
        float width = 1.0F;
        bool focused = false;
    };

    Tracers();

    void render() override;

    [[nodiscard]] bool show_invisibles() const {
        return show_invisibles_.value();
    }
    [[nodiscard]] bool color_by_distance() const {
        return color_by_distance_.value();
    }
    [[nodiscard]] bool highlight_focusing() const {
        return highlight_focusing_.value();
    }
    [[nodiscard]] bool players() const {
        return render_players_.value();
    }
    [[nodiscard]] bool enemy_only() const {
        return on(enemy_only_);
    }
    [[nodiscard]] bool player_distance_check() const {
        return on(player_distance_check_);
    }
    [[nodiscard]] const setting::Range& player_distance() const {
        return player_distance_;
    }
    [[nodiscard]] ImU32 player_color() const {
        return to_u32(player_color_.value());
    }
    [[nodiscard]] bool animals() const {
        return render_animals_.value();
    }
    [[nodiscard]] bool animal_distance_check() const {
        return on(animal_distance_check_);
    }
    [[nodiscard]] const setting::Range& animal_distance() const {
        return animal_distance_;
    }
    [[nodiscard]] ImU32 animal_color() const {
        return to_u32(animal_color_.value());
    }
    [[nodiscard]] bool mobs() const {
        return render_mobs_.value();
    }
    [[nodiscard]] bool mob_distance_check() const {
        return on(mob_distance_check_);
    }
    [[nodiscard]] const setting::Range& mob_distance() const {
        return mob_distance_;
    }
    [[nodiscard]] ImU32 mob_color() const {
        return to_u32(mob_color_.value());
    }

    void publish(std::vector<Shown> shown);

private:
    [[nodiscard]] bool on(const setting::Boolean& setting) const {
        return setting.visible() && setting.value();
    }
    [[nodiscard]] static ImU32 to_u32(const setting::Color::Value& value) {
        return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
    }

    setting::Boolean show_invisibles_{*this, "invisibles", "Invisibles", false};
    setting::Boolean color_by_distance_{*this, "color_by_distance", "Color by distance", false};
    setting::Boolean highlight_focusing_{*this, "highlight_focusing", "Highlight if focusing", false};
    setting::Boolean render_players_{*this, "render_players", "Render Players", true};
    setting::Boolean enemy_only_{*this, "enemy_only", "Enemy Only", false};
    setting::Boolean player_distance_check_{*this, "player_distance_check", "Distance Check", false};
    setting::Range player_distance_{*this, "player_distance", "Player Distance", 0.0, 32.0, 0.0, 256.0, 1.0};
    setting::Color player_color_{*this, "player_color", "Player Color", {0.0F, 150.0F / 255.0F, 1.0F, 1.0F}};
    setting::Boolean render_animals_{*this, "render_animals", "Render Animals", false};
    setting::Boolean animal_distance_check_{*this, "animal_distance_check", "Distance Check", false};
    setting::Range animal_distance_{*this, "animal_distance", "Animal Distance", 0.0, 32.0, 0.0, 256.0, 1.0};
    setting::Color animal_color_{*this, "animal_color", "Animal Color", {1.0F, 1.0F, 1.0F, 1.0F}};
    setting::Boolean render_mobs_{*this, "render_mobs", "Render Mobs", false};
    setting::Boolean mob_distance_check_{*this, "mob_distance_check", "Distance Check", false};
    setting::Range mob_distance_{*this, "mob_distance", "Mob Distance", 0.0, 32.0, 0.0, 256.0, 1.0};
    setting::Color mob_color_{*this, "mob_color", "Mob Color", {1.0F, 154.0F / 255.0F, 0.0F, 1.0F}};

    mutable std::mutex mutex_;
    std::vector<Shown> shown_;
};

}
