#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::player {

class InvCleaner final : public Base {
public:
    InvCleaner();

    [[nodiscard]] bool on_key() const {
        return activation_.index() == 0;
    }
    [[nodiscard]] double delay() const {
        return delay_.random();
    }
    // each only counts in the activation that shows it
    [[nodiscard]] bool open_inventory() const {
        return open_inventory_.visible() && open_inventory_.value();
    }
    [[nodiscard]] bool inventory_only() const {
        return inventory_only_.visible() && inventory_only_.value();
    }
    [[nodiscard]] bool best_items() const {
        return best_items_.value();
    }
    [[nodiscard]] bool remove_negative_potions() const {
        return remove_negative_potions_.value();
    }
    [[nodiscard]] bool remove_food() const {
        return remove_food_.value();
    }
    [[nodiscard]] std::string blacklisted() const {
        return blacklisted_.enabled_names();
    }

private:
    setting::Mode activation_{*this, "activation", "Activation", {"On Key", "Toggle"}};
    setting::Range delay_{*this, "delay", "Delay", 100.0, 120.0, 1.0, 200.0, 1.0};
    setting::Boolean open_inventory_{*this, "open_inventory", "Open Inventory", true};
    setting::Boolean inventory_only_{*this, "inventory_only", "Inventory Only", true};
    setting::Boolean best_items_{*this, "best_items", "Best Items", true};
    setting::Boolean remove_negative_potions_{*this, "remove_negative_potions", "Remove Negative Potions", true};
    setting::Boolean remove_food_{*this, "remove_food", "Remove Food", true};
    setting::List blacklisted_{
        *this,
        "blacklisted",
        "Blacklisted",
        {"stick", "string", "flint", "compass", "feather", "glass_bottle", "enchanting_table", "chest", "anvil"}};
};

}
