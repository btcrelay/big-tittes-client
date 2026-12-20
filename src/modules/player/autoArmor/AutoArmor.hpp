#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Range.hpp"

#include <atomic>
#include <string>

namespace bigtittes::client::feature::impl::player {

class AutoArmor final : public Base {
public:
    AutoArmor();

    [[nodiscard]] std::string detailed_suffix() const override;
    void set_in_combat(bool in_combat) {
        in_combat_ = in_combat;
    }

    [[nodiscard]] bool open_inventory() const {
        return open_inventory_.value();
    }
    [[nodiscard]] bool silent_open() const {
        return silent_open_.visible() && silent_open_.value();
    }
    [[nodiscard]] double silent_move_delay() const {
        return silent_move_delay_.random();
    }
    [[nodiscard]] bool inventory_only() const {
        return inventory_only_.value();
    }
    [[nodiscard]] bool check_durability() const {
        return check_durability_.value();
    }
    [[nodiscard]] bool combat_check() const {
        return combat_check_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.random();
    }

private:
    setting::Boolean open_inventory_{*this, "open_inventory", "Open inventory", true};
    setting::Boolean silent_open_{*this, "silent_open", "Silent open", false};
    setting::Range silent_move_delay_{*this, "silent_move_delay", "Silent move delay", 100.0, 120.0, 50.0, 200.0, 1.0};
    setting::Boolean inventory_only_{*this, "inventory_only", "Inventory only", true};
    setting::Boolean check_durability_{*this, "check_durability", "Check durability", true};
    setting::Boolean combat_check_{*this, "combat_check", "Combat check", false};
    std::atomic_bool in_combat_ = false;
    setting::Range delay_{*this, "delay", "Delay", 100.0, 120.0, 1.0, 200.0, 1.0};
};

}
