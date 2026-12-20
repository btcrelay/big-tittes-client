#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Inventory.hpp"

#include <imgui.h>

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class NameTags final : public Base {
public:
    struct Item {
        engine::sdk::actor::HeldItem stack;
        // "s3", "p4": first letter of each shown enchantment and its level, top to bottom
        std::vector<std::string> enchants;
        bool stackable = false;
    };

    // one tag as the game thread last built it
    struct Shown {
        std::uint32_t identifier = 0;
        float position[3]{};
        float delta[3]{};
        float low[3]{};
        float high[3]{};
        float distance = 0.0F;
        std::string text;
        ImU32 text_color = IM_COL32_WHITE;
        ImU32 background = 0;
        ImU32 border = 0;
        std::vector<engine::sdk::actor::ActiveEffect> effects;
        bool equipment = false;
        std::optional<Item> held;
        std::vector<Item> armor;
        std::optional<Item> off_hand;
    };

    NameTags();

    void render() override;

    [[nodiscard]] bool ignore_invisibles() const {
        return ignore_invisibles_.value();
    }
    [[nodiscard]] bool hide_bots() const {
        return hide_bots_.value();
    }
    [[nodiscard]] bool players() const {
        return render_players_.value();
    }
    [[nodiscard]] bool players_health() const {
        return on(players_health_);
    }
    [[nodiscard]] bool players_distance() const {
        return on(players_distance_);
    }
    [[nodiscard]] bool players_effects() const {
        return on(players_effects_);
    }
    [[nodiscard]] double players_max_distance() const {
        return players_max_distance_.value();
    }
    [[nodiscard]] bool equipment() const {
        return on(equipment_);
    }
    [[nodiscard]] bool strength_indicator() const {
        return on(strength_indicator_);
    }
    [[nodiscard]] bool calculate_effects() const {
        return on(calculate_effects_);
    }
    [[nodiscard]] bool animals() const {
        return render_animals_.value();
    }
    [[nodiscard]] bool animals_health() const {
        return on(animals_health_);
    }
    [[nodiscard]] bool animals_distance() const {
        return on(animals_distance_);
    }
    [[nodiscard]] bool animals_effects() const {
        return on(animals_effects_);
    }
    [[nodiscard]] double animals_max_distance() const {
        return animals_max_distance_.value();
    }
    [[nodiscard]] bool mobs() const {
        return render_mobs_.value();
    }
    [[nodiscard]] bool mobs_health() const {
        return on(mobs_health_);
    }
    [[nodiscard]] bool mobs_distance() const {
        return on(mobs_distance_);
    }
    [[nodiscard]] bool mobs_effects() const {
        return on(mobs_effects_);
    }
    [[nodiscard]] double mobs_max_distance() const {
        return mobs_max_distance_.value();
    }

    void publish(std::vector<Shown> shown);
    [[nodiscard]] bool shows(std::uint32_t identifier) const;

private:
    [[nodiscard]] bool on(const setting::Boolean& setting) const {
        return setting.visible() && setting.value();
    }
    void draw_tag(ImDrawList* draw, const Shown& tag) const;

    setting::Boolean ignore_invisibles_{*this, "ignore_invisibles", "Ignore Invisibles", false};
    setting::Boolean auto_scale_{*this, "auto_scale", "Auto Scale", true};
    setting::Number scale_{*this, "scale", "Scale", 1.0, 0.1, 1.5, 0.1};
    setting::Boolean hide_bots_{*this, "hide_bots", "Hide bots", true};
    setting::Boolean render_players_{*this, "render_players", "Render Players", true};
    setting::Boolean players_health_{*this, "players_health", "Health", false};
    setting::Boolean players_distance_{*this, "players_distance", "Distance", false};
    setting::Boolean players_effects_{*this, "players_effects", "Effects", false};
    setting::Number players_max_distance_{*this, "players_max_distance", "Max Distance", 0.0, 0.0, 250.0, 1.0, "m"};
    setting::Boolean equipment_{*this, "equipment", "Equipment", false};
    setting::Boolean strength_indicator_{*this, "strength_indicator", "Strength Indicator", false};
    setting::Boolean calculate_effects_{*this, "calculate_effects", "Calculate Effects", false};
    setting::Boolean render_animals_{*this, "render_animals", "Render Animals", false};
    setting::Boolean animals_health_{*this, "animals_health", "Health", false};
    setting::Boolean animals_distance_{*this, "animals_distance", "Distance", false};
    setting::Boolean animals_effects_{*this, "animals_effects", "Effects", false};
    setting::Number animals_max_distance_{*this, "animals_max_distance", "Max Distance", 0.0, 0.0, 250.0, 1.0, "m"};
    setting::Boolean render_mobs_{*this, "render_mobs", "Render Mobs", false};
    setting::Boolean mobs_health_{*this, "mobs_health", "Health", false};
    setting::Boolean mobs_distance_{*this, "mobs_distance", "Distance", false};
    setting::Boolean mobs_effects_{*this, "mobs_effects", "Effects", false};
    setting::Number mobs_max_distance_{*this, "mobs_max_distance", "Max Distance", 0.0, 0.0, 250.0, 1.0, "m"};

    mutable std::mutex mutex_;
    std::vector<Shown> shown_;
};

}
