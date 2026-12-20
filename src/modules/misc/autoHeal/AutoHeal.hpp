#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class AutoHeal final : public Base {
public:
    enum class UseMode { silent, legit };
    enum class BowlMode { stack, throw_bowls, none };

    AutoHeal();

    [[nodiscard]] std::string simple_suffix() const override {
        return std::string(mode_.value());
    }

    [[nodiscard]] UseMode mode() const {
        return static_cast<UseMode>(mode_.index());
    }
    [[nodiscard]] bool soup() const {
        return soup_.value();
    }
    // what counts as soup: servers often hand out their own heal item instead of mushroom stew
    [[nodiscard]] std::string soup_items() const {
        return soup_items_.enabled_names();
    }
    [[nodiscard]] BowlMode bowl_mode() const {
        return static_cast<BowlMode>(bowl_mode_.index());
    }
    // 0 based inventory slot (top row first, left to right) the bowls are stacked in
    [[nodiscard]] int bowl_slot() const {
        return static_cast<int>(bowl_slot_.value()) - 1;
    }
    // potions only exist in silent mode
    [[nodiscard]] bool potions() const {
        return mode() == UseMode::silent && potions_.value();
    }
    [[nodiscard]] bool regen() const {
        return regen_.value();
    }
    [[nodiscard]] bool speed() const {
        return speed_.value();
    }
    [[nodiscard]] bool resistance() const {
        return resistance_.value();
    }
    // 0 based hotbar slot a potion is moved into
    [[nodiscard]] int refill_slot() const {
        return static_cast<int>(slot_.value()) - 1;
    }
    [[nodiscard]] bool custom_items() const {
        return use_custom_.value();
    }
    [[nodiscard]] std::string healing_items() const {
        return healing_items_.enabled_names();
    }
    [[nodiscard]] bool replace() const {
        return replace_.value();
    }
    [[nodiscard]] double health() const {
        return health_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.value();
    }
    [[nodiscard]] double swap_delay() const {
        return swap_delay_.random();
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Silent", "Legit"}, 1};
    setting::Boolean soup_{*this, "soup", "Soup", false};
    setting::List soup_items_{*this, "soup_items", "Soup Items", {"mushroom_stew"}};
    setting::Mode bowl_mode_{*this, "bowl_mode", "Bowl Mode", {"Stack", "Throw", "None"}};
    setting::Number bowl_slot_{*this, "bowl_slot", "Bowl Slot", 9.0, 1.0, 27.0, 1.0};
    setting::Boolean potions_{*this, "potions", "Potions", false};
    setting::Boolean regen_{*this, "regen", "Regen", true};
    setting::Boolean speed_{*this, "speed", "Speed", false};
    setting::Boolean resistance_{*this, "resistance", "Resistance", false};
    setting::Number slot_{*this, "slot", "Slot", 6.0, 1.0, 9.0, 1.0};
    setting::Boolean use_custom_{*this, "use_custom_items", "Use Custom Items", false};
    setting::List healing_items_{*this, "healing_items", "Healing Items", {"skull"}};
    setting::Boolean replace_{*this, "replace", "Replace", false};
    setting::Number health_{*this, "health", "Health", 17.0, 1.0, 20.0, 1.0, "HP"};
    setting::Number delay_{*this, "delay", "Delay", 500.0, 50.0, 1000.0, 50.0, "ms"};
    setting::Range swap_delay_{*this, "swap_delay", "Swap Delay", 75.0, 125.0, 0.0, 200.0, 5.0};
};

}
