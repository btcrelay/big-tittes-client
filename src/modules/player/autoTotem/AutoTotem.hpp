#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <atomic>
#include <random>

namespace bigtittes::client::feature::impl::player {

class AutoTotem final : public Base {
public:
    AutoTotem();

    void render() override;

    [[nodiscard]] bool hover() const { return mode_.index() == 1; }
    [[nodiscard]] double hover_delay() const { return hover_delay_.value(); }
    [[nodiscard]] bool double_hand() const { return double_hand_.value(); }
    [[nodiscard]] bool uses_offhand_whitelist() const { return offhand_whitelist_.value(); }
    [[nodiscard]] std::string offhand_items() const { return offhand_items_.enabled_names(); }
    [[nodiscard]] bool open_inventory() const {
        return open_inventory_.value();
    }
    [[nodiscard]] bool silent_open() const {
        return !hover() && silent_open_.visible() && silent_open_.value();
    }
    [[nodiscard]] double silent_move_delay() const {
        return silent_move_delay_.random();
    }
    [[nodiscard]] bool close_inventory() const {
        return close_inventory_.visible() && close_inventory_.value();
    }
    [[nodiscard]] bool inventory_only() const {
        return inventory_only_.value();
    }
    [[nodiscard]] bool random_slot() const {
        return random_slot_.value();
    }
    // the wait before the next step, with the human-looking spread when Extra randomization is on
    [[nodiscard]] double delay();

    // totems carried, offhand included, as the game thread last counted them; -1 when unknown
    void set_totem_count(int count) {
        totem_count_ = count;
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Auto", "Hover"}};
    setting::Boolean open_inventory_{*this, "open_inventory", "Auto open inventory", true};
    setting::Boolean silent_open_{*this, "silent_open", "Silent open", false};
    setting::Range silent_move_delay_{*this, "silent_move_delay", "Silent move delay", 100.0, 120.0, 50.0, 200.0, 1.0};
    setting::Boolean close_inventory_{*this, "close_inventory", "Auto close inventory", true};
    setting::Number hover_delay_{*this, "hover_delay", "Hover delay", 50.0, 0.0, 500.0, 1.0, " ms"};
    setting::Boolean double_hand_{*this, "double_hand", "Double hand", false};
    setting::Boolean offhand_whitelist_{*this, "offhand_whitelist", "Offhand whitelist", false};
    setting::List offhand_items_{*this, "offhand_items", "Offhand items", {"shield"}};
    setting::Boolean inventory_only_{*this, "inventory_only", "Inventory only", false};
    setting::Boolean random_slot_{*this, "random_slot", "Random slot", true};
    setting::Range delay_{*this, "delay", "Delay", 25.0, 50.0, 0.0, 200.0, 1.0};
    setting::Boolean extra_randomization_{*this, "extra_randomization", "Extra randomization", true};
    setting::Boolean show_totem_count_{*this, "show_totem_count", "Show totem count", false};

    std::atomic<int> totem_count_ = -1;
    std::mt19937 random_{std::random_device{}()};
};

}
